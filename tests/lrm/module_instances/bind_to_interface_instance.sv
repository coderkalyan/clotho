// 23.11: a bind can target a single instance of an interface.
interface bus #(parameter int ID = 0) ();
  int id = ID;
endinterface

interface probe(input integer id);
  initial begin
    #1;
    #id $display("bound into %0d", id);
  end
endinterface

module top;
  bus #(1) b1();
  bus #(2) b2();
endmodule

bind top.b2 probe p(id);
