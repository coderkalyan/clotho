// 25.5.4, 10.4.2, 11.4.2: every form of procedural assignment works on a port
// that is a part-select, keeps to its bits, and wakes a process that waits on
// the same variable through another modport.
interface bus;
  logic [7:0] r;
  modport wr (output .lo(r[3:0]), .hi(r[7:4]));
  modport rd (input .sw({r[3:0], r[7:4]}));
endinterface

module writer (bus.wr p);
  initial begin
    p.lo = 4'h0;
    p.hi = 4'h0;
    #2 p.hi = 4'ha;
    #1 p.lo <= 4'h5;
    #1 p.hi++;
    #1 p.hi += 4'h6;
  end
endmodule

module reader (bus.rd p);
  string form [2:5] = '{"blocking", "nonblocking", "increment", "compound"};
  initial begin
    #1;
    forever begin
      @(p.sw);
      $display("%s: %h", form[$time], p.sw);
    end
  end
endmodule

module top;
  bus b();
  writer w(.p(b));
  reader r(.p(b));
endmodule
