// 8.21 note: a method without a statement is an implementation; it completes the class
// and returns the default value of its return type.
module t;
  virtual class BasePacket;
    pure virtual function integer send(bit [31:0] data);
  endclass

  class EtherPacket extends BasePacket;
    virtual function integer send(bit [31:0] data);
    endfunction
  endclass

  initial begin
    BasePacket p;
    EtherPacket e;
    integer r;
    e = new;
    p = e;
    r = p.send(32'd5);
    $display("unknown %0d", r === 'x);
  end
endmodule
