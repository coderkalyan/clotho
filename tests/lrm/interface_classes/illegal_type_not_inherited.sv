interface class I;
  typedef enum {ONE, TWO, THREE} t1_t;
endclass

class C implements I;
  t1_t v;
endclass

module top;
endmodule
