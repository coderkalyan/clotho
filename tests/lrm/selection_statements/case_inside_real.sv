// 12.5.4 with 11.4.13: a real case expression is compared as a real, not
// converted to an integer.
module top;
  task check(real r);
    case (r) inside
      [1.0:2.0]: $display("%.2f: in range", r);
      default:   $display("%.2f: default", r);
    endcase
  endtask

  initial begin
    check(1.50);
    check(2.25);
    check(0.75);
  end
endmodule
