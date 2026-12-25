// type(this) is a type reference like any other: a variable declared with it needs var.
module top;
  class C;
    static type(this) m_inst;
  endclass
  initial $display("done");
endmodule
