// 25.5, 23.3.3.2: a method that changes a queue is a write, so it cannot be called
// on a queue listed as input.
interface bus;
  int q [$];
  modport rd (input q);
endinterface

module reader (bus.rd p);
  initial begin
    #1 $display("size=%0d", p.q.size());
    p.q.push_back(4); // illegal
  end
endmodule

module top;
  bus b();
  reader r(.p(b));
endmodule
