// 6.18: a typedef takes a type through an interface port, not from an instance by name.
interface bus;
  typedef logic [7:0] word_t;
endinterface

module top;
  bus i();
  typedef i.word_t my_word_t;
endmodule
