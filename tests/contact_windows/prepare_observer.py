"""Build two private copies of the existing offline tests with an observation sink."""
from pathlib import Path
import argparse


def sub(source, old, new):
    if source.count(old) != 1:
        raise ValueError(f"Replay source changed at {old!r}")
    return source.replace(old, new)


def project(path):
    pmx = path.name == 'pmx_skirt_replay.cpp'
    source = path.read_text("utf-8-sig")
    include = '#include "contact_observer.hpp"\n'
    if pmx:
        source = sub(source, "namespace {", include + "namespace {")
        source = sub(source, "const std::vector<T::Triangle>& body){",
                     "const std::vector<T::Triangle>& body,ReplayContact::Tally& tally){")
        source = sub(source, "intersections(after,s.triangles,tris)",
                     "intersections(after,s.triangles,tris,observer.after)")
        source = sub(source, "intersections(before,s.triangles,tris)",
                     "intersections(before,s.triangles,tris,observer.before)")
        source = sub(source, "    size_t count=capture?",
                     "    ReplayContact::Observer observer;\n    size_t count=capture?")
        source = sub(source, '        out["frames"].push_back',
                     '        observer.emit(cloth,frame,sharp,created,flips,stretch);\n        out["frames"].push_back')
    else:
        source = sub(source, "namespace {", include + "namespace {")
        source = sub(source, "const RigPlan& plan){\n    std::vector<T::Triangle> body;",
                     "const RigPlan& plan,ReplayContact::Tally& tally){\n    std::vector<T::Triangle> body;")
        source = sub(source, "    for(size_t step=0;step<steps;++step){",
                     "    ReplayContact::Observer observer;\n    for(size_t step=0;step<steps;++step){")
        source = sub(source, "        auto legs=thighHits(world,cloth,rig,plan);", """
        auto pre=cloth.posed;
        for(auto& v:pre)v=C::add(v,cloth.origin);
        thighHits(pre,cloth,rig,plan,observer.before);
        auto legs=thighHits(world,cloth,rig,plan,observer.after);
        observer.emit(cloth,frame,row.sharp,row.created,row.flips,row.stretch);""")
    source = sub(source, "    if(body.empty())return 0;",
                 "    tally.body=body.size();\n    if(body.empty())return 0;")
    return sub(source, "        hits+=crossed;", "        tally.record(crossed);\n        hits+=crossed;")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repo", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    for name in ("pmx_skirt_replay.cpp", "external_cloth_replay.cpp"):
        code = project(args.repo / "tests" / name)
        with (args.out / name).open("x", encoding="utf-8", newline="\n") as f:
            f.write(code)
