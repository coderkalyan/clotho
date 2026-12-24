// 8.20, 8.22, 13.3: a virtual task may consume time; the caller waits for the task of
// the object, which keeps its object when the handle changes meanwhile.
module t;
  virtual class Runner;
    pure virtual task run(int id);
    virtual function string name();
      return "runner";
    endfunction
  endclass

  class Slow extends Runner;
    virtual task run(int id);
      $display("%0d %s %0d starts", $time, name(), id);
      #5;
      $display("%0d %s %0d ends", $time, name(), id);
    endtask
    virtual function string name();
      return "slow";
    endfunction
  endclass

  class Fast extends Runner;
    virtual task run(int id);
      $display("%0d %s %0d starts", $time, name(), id);
      #2;
      $display("%0d %s %0d ends", $time, name(), id);
    endtask
    virtual function string name();
      return "fast";
    endfunction
  endclass

  initial begin
    Runner r;
    Slow s;
    Fast f;
    s = new;
    f = new;
    r = s;
    fork
      r.run(1);
    join_none
    #1;
    r = f;
    r.run(2);
    $display("%0d second call returned", $time);
    wait fork;
    $display("%0d first call returned", $time);
  end
endmodule
