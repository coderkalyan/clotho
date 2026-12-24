interface class PutImp #(type T = logic);
  pure virtual function void put(T a);
endclass

interface class GetImp #(type T = logic);
  pure virtual function T get();
endclass

interface class PutGet extends PutImp#(int), GetImp#(int); endclass

module top;
endmodule
