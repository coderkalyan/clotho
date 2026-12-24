interface class PutImp #(type PUT_T = logic);
  pure virtual function void put(PUT_T a);
endclass

interface class GetImp #(type GET_T = logic);
  pure virtual function GET_T get();
endclass

class MyQueue #(type T = logic);
  T q[$];
endclass

virtual class XFifo #(type T_in = logic, type T_out = logic)
    extends MyQueue#(T_out)
    implements PutImp#(T_in), GetImp#(T_out);
  pure virtual function T_out translate(T_in a);
  virtual function void put(T_in a);
    q.push_back(translate(a));
  endfunction
  virtual function T_out get();
    return q.pop_front();
  endfunction
endclass

class Scale extends XFifo#(byte, int);
  virtual function int translate(byte a);
    return a * 1000;
  endfunction
endclass

module top;
  Scale s;
  PutImp#(byte) p;
  GetImp#(int) g;
  initial begin
    s = new;
    p = s;
    g = s;
    p.put(-5);
    $display("size=%0d", s.q.size());
    $display("get=%0d", g.get());
  end
endmodule
