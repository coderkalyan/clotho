// 4.6 b): updates to overlapping parts of a variable, and to the whole of it, are
// performed in one common execution order.
module top;
  logic [7:0] v;

  initial begin
    v[3:0] <= 4'h0;
    v <= 8'hff;
    v[7:4] <= 4'h3;
    #1 $display("v=%h", v);
  end
endmodule
