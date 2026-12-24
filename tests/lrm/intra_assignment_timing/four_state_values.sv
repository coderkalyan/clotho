// The held value keeps its x and z bits, for a whole vector and for a part-select.
module t;
  logic [3:0] w1 = 4'h0, w2 = 4'h0;
  logic [7:0] v1 = 8'h00, v2 = 8'h00;
  initial begin
    w1 = #1 4'bxz01;
    $display("blocking whole %b", w1);
    v1[3:0] = #1 4'bz1x0;
    $display("blocking part %b", v1);
    w2 <= #1 4'bxz01;
    v2[3:0] <= #1 4'bz1x0;
    #2 $display("nonblocking whole %b", w2);
    $display("nonblocking part %b", v2);
  end
endmodule
