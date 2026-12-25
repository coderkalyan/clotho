// 20.11: $asserton is $assertcontrol(3, 15, 7): it re-enables assertions but not violation reports.
module top;
  bit x, y;

  initial begin
    $assertcontrol(4);
    $asserton;
    #1 x = 1;
    y = 1;
    a1: assert (x) $display("assertion ran");
    unique if (x) $display("first");
    else if (y) $display("second");
  end
endmodule
