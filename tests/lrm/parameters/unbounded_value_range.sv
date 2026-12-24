// 6.20.7: a parameter that is $ stands for $ in a value range, with no numeric value of its own.
module m #(parameter int LO = $, parameter int HI = $);
  task show(logic [63:0] x);
    $display("%b %b", x inside {[5:HI]}, x inside {[LO:5]});
  endtask
  task show_signed(int y);
    $display("signed %b", y inside {[LO:5]});
  endtask
endmodule
module top;
  m u();
  initial begin
    u.show(4);
    u.show(5);
    u.show(64'hFFFF_FFFF_FFFF_FFFF);
    u.show_signed(-7);
  end
endmodule
