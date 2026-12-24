// An uninitialized virtual interface is null wherever it is stored.
interface bus;
  logic x;
endinterface

class holder;
  virtual bus v;
endclass

module top;
  bus b();
  virtual bus v;

  function automatic bit automatic_is_null();
    virtual bus l;
    return l == null;
  endfunction

  initial begin
    holder h;
    virtual bus d[];
    h = new;
    d = new[1];
    $display("static %b", v == null);
    $display("automatic %b", automatic_is_null());
    $display("property %b", h.v == null);
    $display("element %b", d[0] == null);
  end
endmodule
