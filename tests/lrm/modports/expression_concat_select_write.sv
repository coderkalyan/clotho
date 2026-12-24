// 25.5.4: an output port that is a concatenation has a packed type of its own, so
// some of its bits can be written, in one element or across two.
interface bus;
  logic [3:0] hi;
  logic [7:0] lo;
  modport mp (output .P({hi, lo}));
endinterface

module drive (bus.mp p);
  initial begin
    #1 p.P = 12'h000;
    p.P[0] = 1'b1;
    #2 p.P[9:6] = 4'b1111;
  end
endmodule

module top;
  bus b();
  drive u(.p(b));
  initial begin
    #2 $display("one bit: hi=%b lo=%b", b.hi, b.lo);
    #2 $display("across elements: hi=%b lo=%b", b.hi, b.lo);
  end
endmodule
