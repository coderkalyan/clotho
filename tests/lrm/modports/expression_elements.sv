// 25.5.4: a port can be a member of a structure or an element of an array, and
// writing it leaves the other members and elements alone.
interface bus;
  typedef struct {
    logic [7:0] f;
    logic [7:0] g;
  } pair_t;
  pair_t s;
  logic [7:0] mem [0:2];
  modport mp (output .F(s.f), .M(mem[1]), input .G(s.g));
endinterface

module drive (bus.mp p);
  initial begin
    #1 p.F = 8'haa;
    p.M = p.G;
  end
endmodule

module top;
  bus b();
  drive u(.p(b));
  initial begin
    b.s.g = 8'h55;
    b.mem[0] = 8'h00;
    b.mem[2] = 8'h02;
    #2 $display("s=%h %h", b.s.f, b.s.g);
    $display("mem=%h %h %h", b.mem[0], b.mem[1], b.mem[2]);
  end
endmodule
