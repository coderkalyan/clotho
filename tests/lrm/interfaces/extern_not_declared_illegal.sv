// 25.7: a task defined by hierarchical name must be declared extern in the interface.
interface bus;
  logic v;
endinterface

module mem(bus p);
  task p.show; endtask
endmodule

module top;
  bus i();
  mem u(.p(i));
endmodule
