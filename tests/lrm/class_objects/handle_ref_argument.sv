// 8.2, 13.5.2: a handle assigned through ref is seen by the caller at once,
// through inout only on return.
class C;
  int x;
endclass

module top;
  C r, i;

  task automatic by_ref(ref C h);
    h = new;
    #2;
  endtask

  task automatic by_inout(inout C h);
    h = new;
    #2;
  endtask

  initial begin
    fork
      by_ref(r);
      by_inout(i);
      #1 $display("during: ref %0d inout %0d", r != null, i != null);
    join
    $display("after: ref %0d inout %0d", r != null, i != null);
  end
endmodule
