module t;
  logic [7:0] v;
  initial begin
    v = 8'd -6;
    $display("%h", v);
  end
endmodule
