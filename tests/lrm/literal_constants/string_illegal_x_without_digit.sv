module t;
  logic [63:0] v;
  initial begin
    v = "\xg";
    $display("%h", v);
  end
endmodule
