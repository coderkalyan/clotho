// 11.4.2, 11.4.3: ++ and -- are arithmetic, so one x or z bit makes the whole result x.
module top;
  logic [3:0] v;
  initial begin
    v = 4'b0x00;
    v++;
    $display("%b", v);
    v = 4'b000z;
    v--;
    $display("%b", v);
  end
endmodule
