// 10.4, 10.4.2: the update writes only the selected bits; the others keep what was
// written between the statement and its update.
module top;
  logic [7:0] v;

  initial begin
    v = 8'h00;
    v[3:0] <= 4'ha;
    v[7:4] = 4'h5;
    #1 $display("v=%h", v);
  end
endmodule
