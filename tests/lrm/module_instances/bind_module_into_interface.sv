// 23.11: only an interface or a checker can be bound into an interface.
interface bus #(parameter int ID = 0) ();
  int id = ID;
endinterface

module mon(input integer d);
endmodule

module top;
  bus #(1) b1();
  bind bus mon p(id);
endmodule
