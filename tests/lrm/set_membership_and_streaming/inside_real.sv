// 11.4.13, 11.3.1: real operands are compared as real values.
module top;
  real r;
  shortreal f = 2.5;
  task check(real v);
    r = v;
    $display("%.2f %b", r, r inside {1.5, [2.25:3.25]});
  endtask
  initial begin
    check(1.5);
    check(1.75);
    check(2.0);
    check(2.25);
    check(3.25);
    check(3.5);
    $display("shortreal in value %b", f inside {2.5});
    $display("shortreal in range %b", f inside {[2.0:2.4]});
  end
endmodule
