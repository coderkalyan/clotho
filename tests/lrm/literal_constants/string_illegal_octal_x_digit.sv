module t;
  logic [63:0] v;
  initial begin
    v = "\1x";
    $display("%h", v);
  end
endmodule
