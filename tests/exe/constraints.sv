// Built into an executable by `clotho build` and run (CMakeLists.txt, test
// `exe_constraints`): the runtime's solves, one over sizes and a guard among
// them, link into an executable.
class item;
    rand bit [7:0] len;
    rand bit [7:0] data[];
    constraint c {
        len == 3;
        if (len > 2) data.size() == len;
        foreach (data[i]) data[i] == i + len;
    }
endclass

module top;
    initial begin
        automatic item it = new;
        if (!it.randomize())
            $fatal(1, "exe: no solution");
        $display("constraints: ok %0d %p", it.len, it.data);
        $finish;
    end
endmodule
