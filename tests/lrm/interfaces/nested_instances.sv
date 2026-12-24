// 25.3, 23.6: an interface may contain an array of interface instances, reached by name.
interface channel;
  logic [7:0] v;
endinterface

interface pair;
  channel ch[2:1]();
endinterface

module m(pair p);
  initial #1 p.ch[1].v = p.ch[2].v + 8'd1;
endmodule

module top;
  pair i();
  m u(.p(i));
  initial begin
    i.ch[2].v = 8'd20;
    #2 $display("ch[2]=%0d ch[1]=%0d", i.ch[2].v, i.ch[1].v);
  end
endmodule
