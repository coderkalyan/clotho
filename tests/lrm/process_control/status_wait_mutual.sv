// 9.4.3, 4.5: two processes that wait on each other's status let time advance.
module t;
  process a, b;
  bit go = 0;
  bit a_went_on = 0, b_went_on = 0;

  initial begin
    a = process::self();
    #1;
    wait (b.status() == process::FINISHED || go);
    a_went_on = 1;
  end

  initial begin
    b = process::self();
    #1;
    wait (a.status() == process::FINISHED || go);
    b_went_on = 1;
  end

  initial begin
    #5 $display("went on before go: %0d %0d", a_went_on, b_went_on);
    go = 1;
    #1 $display("went on after go: %0d %0d", a_went_on, b_went_on);
  end
endmodule
