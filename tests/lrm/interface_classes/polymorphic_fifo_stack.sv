interface class PutImp #(type PUT_T = logic);
  pure virtual function void put(PUT_T a);
endclass

interface class GetImp #(type GET_T = logic);
  pure virtual function GET_T get();
endclass

class Fifo #(type T = logic) implements PutImp#(T), GetImp#(T);
  T q[$];
  virtual function void put(T a);
    q.push_back(a);
  endfunction
  virtual function T get();
    return q.pop_front();
  endfunction
endclass

class Stack #(type T = logic) implements PutImp#(T), GetImp#(T);
  T q[$];
  virtual function void put(T a);
    q.push_front(a);
  endfunction
  virtual function T get();
    return q.pop_front();
  endfunction
endclass

module top;
  Fifo#(int) f;
  Stack#(int) s;

  function automatic void drive(string name, PutImp#(int) p, GetImp#(int) g);
    int first, second;
    p.put(1);
    p.put(2);
    first = g.get();
    second = g.get();
    $display("%s %0d %0d", name, first, second);
  endfunction

  initial begin
    f = new;
    s = new;
    drive("fifo", f, f);
    drive("stack", s, s);
  end
endmodule
