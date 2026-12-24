// 20.10 (Syntax 20-11): every form of the severity tasks compiles, and reports nothing when not executed.
module top;
  logic never = 0;
  int v = 7;
  initial begin
    if (never) begin
      $info;
      $info();
      $info("v=%0d in %m", v);
      $warning;
      $warning();
      $warning("v=", v, , "end");
      $error;
      $error();
      $error(v);
      $fatal;
      $fatal(0);
      $fatal(1, "v=%0d", v);
      $fatal(2, "v=", v);
    end
    assert (v == 7) $display("pass"); else $fatal(1, "v is %0d", v);
    $display("done");
  end
endmodule
