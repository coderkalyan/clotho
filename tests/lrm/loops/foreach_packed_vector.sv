// 12.7.3: the array may have packed dimensions only.
module t;
  logic [2:0] v;

  initial begin
    v = 3'b011;
    foreach (v[i]) $display("%0d %b", i, v[i]);
  end
endmodule
