// output and ref arguments change the caller's handle.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v, w;

  task automatic get(output virtual bus o);
    o = b;
  endtask

  function automatic void swap(ref virtual bus p, ref virtual bus q);
    virtual bus t;
    t = p;
    p = q;
    q = t;
  endfunction

  initial begin
    v = a;
    get(w);
    $display("output %b", w == b);
    swap(v, w);
    $display("ref %b %b", v == b, w == a);
  end
endmodule
