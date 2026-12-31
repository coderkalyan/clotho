// post_randomize() of a class outside every module can use the handle of its object (18.6.2,
// 25.9).
interface bus;
  int n = 0;
endinterface

class item;
  rand int x;
  virtual bus v;
  function void post_randomize();
    v.n++;
  endfunction
endclass

module top;
  bus b();
  item t;
  initial begin
    t = new;
    t.v = b;
    if (t.randomize() == 0) $display("randomize fails");
    $display("%0d", b.n);
  end
endmodule
