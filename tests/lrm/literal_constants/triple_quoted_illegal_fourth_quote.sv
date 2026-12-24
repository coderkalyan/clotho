module t;
  logic [63:0] v;
  initial begin
    v = """a"""" /*";*/;
    $display("%h", v);
  end
endmodule
