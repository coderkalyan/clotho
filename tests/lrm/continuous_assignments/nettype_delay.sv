// A net of a user-defined nettype takes a single delay, used for every change.
module top;
  nettype logic [3:0] bus_t;
  logic [3:0] a;
  bus_t m;
  bus_t #4 n = a;
  assign #4 m = a;
  initial begin
    a = 4'b0101;
    #50 a = 4'b0000;
    #3 $display("+3 m=%b n=%b", m, n);
    #2 $display("+5 m=%b n=%b", m, n);
    #20 a = 4'bzzzz;
    #3 $display("+3 m=%b n=%b", m, n);
    #2 $display("+5 m=%b n=%b", m, n);
  end
endmodule
