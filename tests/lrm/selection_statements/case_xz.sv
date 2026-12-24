// 12.5: x and z each match only themselves. The task is Example 2.
module top;
  task check(logic sig);
    case (sig)
      1'bz:    $display("signal is floating");
      1'bx:    $display("signal is unknown");
      default: $display("signal is %b", sig);
    endcase
  endtask

  initial begin
    check(1'b0);
    check(1'b1);
    check(1'bx);
    check(1'bz);
  end
endmodule
