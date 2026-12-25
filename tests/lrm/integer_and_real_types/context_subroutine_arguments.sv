// 10.8: input, output and inout arguments convert at the call and at the return.
module top;
  int from_out, both;
  task automatic convert(input int a, output real o, inout real io);
    $display("input %0d", a);
    o = 3.5;
    io = io / 2;
  endtask
  initial begin
    both = 5;
    convert(2.5, from_out, both);
    $display("output %0d", from_out);
    $display("inout %0d", both);
  end
endmodule
