// 6.24.3: this can be cast even if the local member belongs to a base class; the member is included.
module top;
  class B;
    local byte a = 8'h01;
  endclass
  class D extends B;
    byte b = 8'h02;
    function shortint raw();
      return shortint'(this);
    endfunction
  endclass
  D d;
  initial begin
    d = new;
    $display("%h", d.raw());
  end
endmodule
