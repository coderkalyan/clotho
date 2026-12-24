// 15.4.5 to 15.4.8 with 13.5.2, 9.4.2 and 10.3: a message written through the ref
// argument is a change of the variable like any other. Event controls and
// continuous assignments that read the variable respond.
module top;
  mailbox #(int) m = new;
  int v, copy, other;

  assign copy = v;

  always @(v) $display("v changed to %0d at %0d", v, $time);

  initial begin
    m.get(v);
    #2 m.peek(v);
  end

  initial begin
    #5 m.put(int'(7));
    #1 $display("copy after get: %0d", copy);
    #4 m.put(int'(8));
    #1 $display("copy after peek: %0d", copy);
    m.get(other);
    m.put(int'(9));
    #4 void'(m.try_peek(v));
    #1 $display("copy after try_peek: %0d", copy);
    m.get(other);
    m.put(int'(10));
    #4 void'(m.try_get(v));
    #1 $display("copy after try_get: %0d", copy);
  end
endmodule
