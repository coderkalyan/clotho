module t;
  logic [7:0] v [0:1];
  initial begin
    v = "AB";
    $display("%h %h", v[0], v[1]);
  end
endmodule
