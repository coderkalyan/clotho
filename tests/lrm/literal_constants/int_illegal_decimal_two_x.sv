module t;
  logic [7:0] v;
  initial begin
    v = 8'dxx;
    $display("%h", v);
  end
endmodule
