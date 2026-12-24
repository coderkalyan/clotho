// 8.25: the size and the element type of an array property come from the parameters of
// its specialization, as do the types its methods take and return.
class Vec #(type T = int, int N = 4);
  T data [N];
  function void set(int i, T v);
    data[i] = v;
  endfunction
  function T get(int i);
    return data[i];
  endfunction
  function int size();
    return $size(data);
  endfunction
endclass

module t;
  Vec #(int, 3) a = new;
  Vec #(byte, 2) b = new;
  initial begin
    a.set(0, 100);
    a.set(2, 8'hC8);
    b.set(1, 8'hC8);
    $display("int elements %0d %0d %0d", a.get(0), a.get(1), a.get(2));
    $display("byte elements %0d %0d", b.get(0), b.get(1));
    $display("sizes %0d %0d", a.size(), b.size());
  end
endmodule
