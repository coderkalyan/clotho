// 20.11: the scope list applies to violation reports: On for u2 leaves u1 off.
module sub;
  bit x, y;
  event go;

  initial begin
    @(go);
    unique if (x) $display("first");
    else if (y) $display("second");
  end
endmodule

module top;
  sub u1();
  sub u2();

  initial begin
    $assertcontrol(4, 32);
    $assertcontrol(3, 32, 7, 0, top.u2);
    #1 u1.x = 1;
    u1.y = 1;
    -> u1.go;
  end
endmodule
