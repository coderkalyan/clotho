// 9.7, 9.3.2, 9.6.1: a suspended process has not terminated. Its delay would end at 5;
// it is resumed at 10 and terminates then.
module t;
  process child[3];
  int went_on[3];

  initial begin
    fork
      begin
        fork
          begin
            child[0] = process::self();
            #5;
          end
        join
        went_on[0] = $time;
      end
      begin
        fork
          begin
            child[1] = process::self();
            #5;
          end
        join_none
        wait fork;
        went_on[1] = $time;
      end
      begin
        child[2] = process::self();
        #5;
      end
      begin
        wait (child[2] != null);
        child[2].await();
        went_on[2] = $time;
      end
    join_none
    #1;
    foreach (child[i]) child[i].suspend();
    #9;
    foreach (child[i]) child[i].resume();
    #5;
    $display("join: went on at %0d", went_on[0]);
    $display("wait fork: went on at %0d", went_on[1]);
    $display("await: went on at %0d", went_on[2]);
  end
endmodule
