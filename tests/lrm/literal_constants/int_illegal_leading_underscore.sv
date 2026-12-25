module t;
  logic [7:0] v;
  initial begin
    v = 8'h_ff;
    $display("%h", v);
  end
endmodule
