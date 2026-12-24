// 25.5, 23.3.3: a queue can be listed as output, which allows methods that change
// it, and as input, which allows reading it.
interface bus;
  int q [$];
  modport wr (output q);
  modport rd (input q);
endinterface

module writer (bus.wr p);
  initial begin
    #1 p.q.push_back(4);
    p.q.push_back(5);
  end
endmodule

module reader (bus.rd p);
  initial #2 $display("input: size=%0d q[1]=%0d", p.q.size(), p.q[1]);
endmodule

module top;
  bus b();
  writer w(.p(b));
  reader r(.p(b));
  initial #3 $display("instance: size=%0d q[0]=%0d", b.q.size(), b.q[0]);
endmodule
