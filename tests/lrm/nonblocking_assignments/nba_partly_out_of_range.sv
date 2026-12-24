// 11.5.1 with 10.4.2: an update to a part-select partly out of range writes only
// the bits in range, as placed when the statement executed.
module top;
  logic [7:0] v;
  int i;

  initial begin
    v = 8'h00;
    i = 6;
    v[i +: 4] <= 4'b0111;
    i = 0;
    #1 $display("v=%b", v);
  end
endmodule
