// 11.4.13: tolerance ranges around a real A are real, whatever the type of the left operand.
module top;
  real r;
  int i;
  task absolute(real v);
    r = v;
    $display("absolute %.2f %b", r, r inside {[5.0 +/- 0.5]});
  endtask
  task relative(real v);
    r = v;
    $display("relative %.2f %b", r, r inside {[7.0 +%- 25]});
  endtask
  initial begin
    absolute(4.25);
    absolute(4.5);
    absolute(5.5);
    absolute(5.75);
    relative(5.0);
    relative(5.25);
    relative(8.75);
    relative(9.0);
    for (i = 5; i <= 8; i++)
      $display("integral value, real A %0d %b", i, i inside {[6.5 +/- 1.25]});
  end
endmodule
