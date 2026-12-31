// Ruling on 11.4.14.1 and 8.19: a constant property is in the stream of its object. An unpack may give an instance
// constant its one value in the constructor.
module top;
  class C;
    const byte id;
    byte a;
    function new(shortint v);
      {>>{this}} = v;
    endfunction
  endclass
  C c;
  shortint v;
  initial begin
    c = new(16'hAABB);
    v = {>>{c}};
    $display("%h", v);
  end
endmodule
