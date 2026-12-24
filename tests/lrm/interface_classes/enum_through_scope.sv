interface class IntfC;
  typedef enum {ONE, TWO, THREE} t1_t;
  pure virtual function t1_t funcC();
endclass

class ClassA implements IntfC;
  virtual function IntfC::t1_t funcC();
    return IntfC::TWO;
  endfunction
endclass

module top;
  ClassA a;
  IntfC h;
  IntfC::t1_t r;
  initial begin
    a = new;
    h = a;
    r = h.funcC();
    $display("%s %0d", r.name(), r);
  end
endmodule
