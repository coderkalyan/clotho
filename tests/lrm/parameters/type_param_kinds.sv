// 6.20.3: variables, arguments and results of a type parameter behave as the overriding type does.
module m #(type T = int);
  T v, w;
  function automatic T id(T x);
    return x;
  endfunction
  task copy();
    w = id(v);
  endtask
endmodule
module top;
  typedef int queue_t [$];
  class C;
    int a;
  endclass
  m #(string) ms();
  m #(queue_t) mq();
  m #(C) mc();
  m #(real) mr();
  initial begin
    ms.v = "ab";
    ms.copy();
    ms.v = "abc";
    $display("string %0d %0d", ms.w.len(), ms.v.len());
    mq.v = '{1, 2};
    mq.copy();
    mq.v.push_back(3);
    $display("queue %0d %0d", mq.w.size(), mq.v.size());
    mc.v = new;
    mc.copy();
    mc.v.a = 5;
    $display("class %0d", mc.w.a);
    mr.v = 1.5;
    mr.copy();
    mr.v = 2.5;
    $display("real %f %f", mr.w, mr.v);
  end
endmodule
