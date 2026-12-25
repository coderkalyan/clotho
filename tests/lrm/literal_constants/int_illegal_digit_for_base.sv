module t;
  logic [7:0] v;
  initial begin
    v = 8'o18;
    $display("%h", v);
  end
endmodule
