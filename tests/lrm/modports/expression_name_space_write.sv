// 25.5.4: writing an output port writes the variable it names, not the interface
// item that has the name of the port.
interface bus;
  logic [7:0] a = 8'h11, b;
  modport swapped (output .a(b), input .b(a));
endinterface

module drive (bus.swapped p);
  initial #1 p.a = p.b + 8'h01;
endmodule

module top;
  bus i();
  drive u(.p(i));
  initial #2 $display("a=%h b=%h", i.a, i.b);
endmodule
