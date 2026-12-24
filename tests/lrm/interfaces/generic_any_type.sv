// 23.3.3.4, 25.3.3: two identical instances of a module, each with its own interface type.
interface narrow;
  logic [3:0] v = 4'h9;
  function int enc(input int x);
    return x + 1;
  endfunction
endinterface

interface wide;
  logic [15:0] v = 16'habcd;
  function int enc(input int x);
    return x * x;
  endfunction
endinterface

module probe(interface p);
  logic [$bits(p.v)-1:0] got;
  int e;
  initial begin
    #1 got = p.v;
    e = p.enc(5);
  end
endmodule

module top;
  narrow n();
  wide w();
  probe a(.p(n));
  probe b(.p(w));
  initial begin
    #2 $display("narrow: bits=%0d v=%h enc=%0d", $bits(a.got), a.got, a.e);
    $display("wide: bits=%0d v=%h enc=%0d", $bits(b.got), b.got, b.e);
  end
endmodule
