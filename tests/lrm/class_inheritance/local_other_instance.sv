// 8.18: a method may use the local members of another object of its class.
module t;
  class Packet;
    local int i;
    function new(int v);
      i = v;
    endfunction
    local function int twice();
      return i * 2;
    endfunction
    function int compare(Packet other);
      return this.i == other.i;
    endfunction
    function int other_twice(Packet other);
      return other.twice();
    endfunction
  endclass

  initial begin
    Packet a;
    Packet b;
    Packet c;
    a = new(4);
    b = new(4);
    c = new(5);
    $display("equal %0d", a.compare(b));
    $display("different %0d", a.compare(c));
    $display("method %0d", a.other_twice(c));
  end
endmodule
