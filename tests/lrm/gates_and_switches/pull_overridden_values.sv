// 28.10: a pull source is permanent, so its value returns when a stronger driver turns off.
module top;
  logic en;
  wire up, down;
  pullup u1 (up);
  pulldown u2 (down);
  bufif1 g1 (up, 1'b0, en);
  bufif1 g2 (down, 1'b1, en);
  initial begin
    en = 1'b0;
    #1 $display("off pullup=%b pulldown=%b", up, down);
    en = 1'b1;
    #1 $display("on  pullup=%b pulldown=%b", up, down);
    en = 1'b0;
    #1 $display("off pullup=%b pulldown=%b", up, down);
  end
endmodule
