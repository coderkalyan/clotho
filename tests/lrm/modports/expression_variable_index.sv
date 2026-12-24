// 25.5.4, 23.3.3.2: an input port can be any expression. One with a variable
// index follows both the index and the element it selects.
interface bus;
  logic [7:0] mem [0:1];
  int idx = 0;
  modport mp (input .E(mem[idx]));
endinterface

module show (bus.mp p);
  wire [7:0] y;
  assign y = p.E;
endmodule

module top;
  bus b();
  show u(.p(b));
  initial begin
    b.mem[0] = 8'h10;
    b.mem[1] = 8'h20;
    #1 $display("first element %h", u.y);
    b.idx = 1;
    #1 $display("index changed %h", u.y);
    b.mem[1] = 8'h30;
    #1 $display("element changed %h", u.y);
  end
endmodule
