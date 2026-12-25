// 8.18, 8.23: the containing class gets no access to a nested class's local members.
class Outer;
  class Inner;
    local int secret = 1;
  endclass
  function int peek(Inner i);
    return i.secret;
  endfunction
endclass

module t;
  Outer o = new;
  Outer::Inner i = new;
  initial $display("%0d", o.peek(i));
endmodule
