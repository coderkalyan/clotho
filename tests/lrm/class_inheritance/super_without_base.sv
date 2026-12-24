// 8.15: super is used from within a derived class; this class has no base class.
module t;
  class Packet;
    int value;
    function int read();
      return super.value;
    endfunction
  endclass
endmodule
