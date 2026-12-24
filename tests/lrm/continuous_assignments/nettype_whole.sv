// A net of a user-defined nettype is driven whole; an index may select a net of an array.
module top;
  nettype logic [3:0] bus_t;
  logic [3:0] a, b;
  bus_t n;
  bus_t arr [2];
  assign n = a;
  assign arr[0] = a;
  assign arr[1] = b;
  initial begin
    a = 4'b0101; b = 4'b0011;
    #1 $display("n=%b arr=%b,%b", n, arr[0], arr[1]);
    a = 4'b1110;
    #1 $display("n=%b arr=%b,%b", n, arr[0], arr[1]);
  end
endmodule
