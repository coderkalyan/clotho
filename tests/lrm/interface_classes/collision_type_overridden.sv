interface class PutImp #(type T = logic);
  pure virtual function void put(T a);
endclass

interface class GetImp #(type T = logic);
  pure virtual function T get();
endclass

interface class PutGet extends PutImp#(byte), GetImp#(shortint);
  typedef int T;
endclass

class Box implements PutGet;
  shortint v;
  virtual function void put(byte a);
    v = a * 100;
  endfunction
  virtual function shortint get();
    return v;
  endfunction
endclass

module top;
  Box b;
  PutGet pg;
  initial begin
    b = new;
    pg = b;
    pg.put(-3);
    $display("get=%0d", pg.get());
    $display("bits=%0d", $bits(PutGet::T));
  end
endmodule
