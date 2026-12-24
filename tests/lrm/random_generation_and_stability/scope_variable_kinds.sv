// 18.12: any variable visible in the scope can be an argument: formals of
// each direction, automatic and static locals.
module top;
  int by_ref, by_output;

  task automatic t(input int i, ref int r, output int o);
    int a;
    static int s;
    int ok;
    ok = std::randomize(i, r, o, a, s)
         with { i == 1; r == 2; o == 3; a == 4; s == 5; };
    $display("ok=%0d", ok);
    $display("input=%0d automatic=%0d static=%0d", i, a, s);
  endtask

  initial begin
    t(0, by_ref, by_output);
    $display("ref=%0d output=%0d", by_ref, by_output);
  end
endmodule
