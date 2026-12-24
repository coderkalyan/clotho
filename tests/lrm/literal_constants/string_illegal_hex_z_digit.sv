module t;
  logic [63:0] v;
  initial begin
    v = "\x4z";
    $display("%h", v);
  end
endmodule
