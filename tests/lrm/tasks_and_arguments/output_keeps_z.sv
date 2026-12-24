// 13.5, 6.3.1: an output argument is copied out with all four values.
module top;
  logic [3:0] d;

  task automatic give(output logic [3:0] o);
    o = 4'bz1x0;
  endtask

  initial begin
    give(d);
    $display("%b", d);
  end
endmodule
