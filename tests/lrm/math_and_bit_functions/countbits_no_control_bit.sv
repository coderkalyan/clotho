module top;
  logic [3:0] v;
  int n;
  initial begin
    v = 4'b0011;
    n = $countbits(v);
    $display("done");
  end
endmodule
