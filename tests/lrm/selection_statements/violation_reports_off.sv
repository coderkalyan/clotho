// 12.4.2.1 and 12.5.3.1 with 20.11: control type 4 (Off) for unique, unique0
// and priority (32, 64, 128) disables their violation reports. The statements
// still select as usual.
module top;
  logic a = 1, b = 1, c = 1, d = 0;

  initial begin
    $assertcontrol(4, 32 | 64 | 128);
    unique if (a) $display("if a");
    else if (b)   $display("if b");
    unique0 case (a)
      b: $display("case b");
      c: $display("case c");
    endcase
    priority case (a)
      d: $display("case d");
    endcase
    $display("done");
  end
endmodule
