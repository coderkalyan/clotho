// 20.11: a violation report type that is locked while off stays off after On.
module top;
  bit x, y;

  initial begin
    $assertcontrol(4, 32);
    $assertcontrol(1, 32);
    $assertcontrol(3, 32);
    #1 x = 1;
    y = 1;
    unique if (x) $display("first");
    else if (y) $display("second");
  end
endmodule
