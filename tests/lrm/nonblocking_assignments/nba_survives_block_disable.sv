// 9.6.2, 4.9.4: disabling a named block does not cancel an update it has scheduled.
// This is a ruling: 9.6.2 leaves such updates unspecified for a disabled task, and
// says of a block only that the activities enabled within it are terminated.
module top;
  logic a = 1'b0;
  logic b = 1'b0;

  initial begin
    begin : own
      a <= 1'b1;
      disable own;
    end
    #1 $display("disabled by itself a=%b", a);
  end

  initial begin : waiting
    #2 b <= 1'b1;
    #5 $display("not reached");
  end

  initial begin
    #2;
    #0 disable waiting;
    #1 $display("disabled by another process b=%b", b);
  end
endmodule
